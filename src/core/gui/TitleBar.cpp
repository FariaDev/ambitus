#include "TitleBar.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "util/i18n.h"
#ifdef __APPLE__
#include "ambitus/MacWindowButtons.h"
#endif

namespace ambitus {

namespace {
void addClass(GtkWidget* w, const char* c) { gtk_style_context_add_class(gtk_widget_get_style_context(w), c); }

#ifdef __APPLE__
void useSystemButtonsOf(GtkWidget* window, TitleBar* self) {
    macwindow::useSystemWindowButtons(GTK_WINDOW(window), TitleBar::HEIGHT,
                                      [self](bool on) { self->setSystemFullscreen(on); });
}
#endif

GtkWidget* iconButton(const char* icon, const char* action, const char* tooltip) {
    GtkWidget* b = gtk_button_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON);
    if (action) {
        gtk_actionable_set_action_name(GTK_ACTIONABLE(b), action);
    }
    gtk_widget_set_focus_on_click(b, false);
    gtk_widget_set_tooltip_text(b, tooltip);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    addClass(b, "amb-tb-icon");
    return b;
}
}  // namespace

TitleBar::TitleBar(GtkWindow* window, GMenuModel* menu): moreMenu([window] { return window; }), window(window) {
    moreMenu.setFallbackAccels(menu);
    // the tab menu (right button on a tab) closes through this action, with the index of the tab
    if (G_IS_ACTION_MAP(window)) {
        GSimpleAction* closeTab = g_simple_action_new("close-tab", G_VARIANT_TYPE_UINT64);
        g_signal_connect(closeTab, "activate", G_CALLBACK(+[](GSimpleAction*, GVariant* p, TitleBar* self) {
                             self->closeLater(static_cast<size_t>(g_variant_get_uint64(p)));
                         }),
                         this);
        g_action_map_add_action(G_ACTION_MAP(window), G_ACTION(closeTab));
        g_object_unref(closeTab);
    }
    bar = gtk_header_bar_new();
    addClass(bar, "amb-titlebar");
#ifdef __APPLE__
    // macOS: the bar draws no window buttons. The system's are on the window, over the left of the bar, and the tabs
    // start after them (ambitus.css). The style is set once the window exists, and again on each map (GTK may set it)
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(bar), false);
    gtk_header_bar_set_decoration_layout(GTK_HEADER_BAR(bar), ":");
    addClass(bar, "amb-mac");
    // GTK keeps room for a shadow of its own around the window; the one of macOS is outside, and with both the
    // buttons of the system end up out of the window that is seen
    addClass(GTK_WIDGET(window), "amb-mac-window");
    g_signal_connect_after(window, "realize", G_CALLBACK(useSystemButtonsOf), this);
    g_signal_connect_after(window, "map", G_CALLBACK(useSystemButtonsOf), this);
#else
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(bar), true);
#endif

    // left: the tabs (no mark: the Library tab comes first, as in Summa)
    strip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    addClass(strip, "amb-tabs");
    // the tabs get narrower first and then scroll: the window can be made small however many there are
    scroller = gtk_scrolled_window_new(nullptr, nullptr);
    addClass(scroller, "amb-tabs-scroll");
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scroller), true);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroller), MIN_TABS_WIDTH);
    gtk_container_add(GTK_CONTAINER(scroller), strip);
    g_signal_connect(scroller, "scroll-event", G_CALLBACK(+[](GtkWidget* w, GdkEventScroll* e, gpointer) -> gboolean {
                         double dx = 0;
                         double dy = 0;
                         if (!gdk_event_get_scroll_deltas(reinterpret_cast<GdkEvent*>(e), &dx, &dy)) {
                             dy = e->direction == GDK_SCROLL_UP || e->direction == GDK_SCROLL_LEFT ? -1 : 1;
                         }
                         GtkAdjustment* a = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(w));
                         gtk_adjustment_set_value(a, gtk_adjustment_get_value(a) + (dx + dy) * SCROLL_STEP);
                         return true;
                     }),
                     nullptr);
    g_signal_connect_after(strip, "size-allocate",
                           G_CALLBACK(+[](GtkWidget*, GdkRectangle*, TitleBar* self) { self->revealActiveTab(); }),
                           this);
    // a new width moves the tabs: the active one stays in sight
    g_signal_connect(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(scroller)), "changed",
                     G_CALLBACK(+[](GtkAdjustment*, TitleBar* self) { self->revealActiveTab(); }), this);
    GtkWidget* allTabs = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    addClass(allTabs, "amb-tabs-all");
    home = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_pack_start(GTK_BOX(allTabs), home, false, false, 0);
    gtk_box_pack_start(GTK_BOX(allTabs), scroller, true, true, 0);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(bar), allTabs);

    GtkWidget* plus = gtk_button_new_from_icon_name("xopp-plus", GTK_ICON_SIZE_MENU);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(plus), "win.library");
    gtk_widget_set_tooltip_text(plus, _("Open another notebook"));
    gtk_widget_set_valign(plus, GTK_ALIGN_CENTER);
    addClass(plus, "amb-tb-icon");
    gtk_header_bar_pack_start(GTK_HEADER_BAR(bar), plus);

    // no title in the middle: the active tab says it
    gtk_header_bar_set_custom_title(GTK_HEADER_BAR(bar), gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0));

    // right (packed from the right edge): check, menu, only the page, search, page
    check = gtk_button_new_with_label(C_("Send to Summa", "Check"));
    gtk_button_set_image(GTK_BUTTON(check), gtk_image_new_from_icon_name("xopp-check-work-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(check), true);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(check), "win.send-page-to-summa");
    gtk_widget_set_tooltip_text(check, _("Send to Summa, to check the work"));
    gtk_widget_set_valign(check, GTK_ALIGN_CENTER);
    gtk_widget_set_focus_on_click(check, false);
    addClass(check, "amb-tb-check");
    checkColor = gtk_css_provider_new();
    for (GtkWidget* w: {check, gtk_button_get_image(GTK_BUTTON(check))}) {
        gtk_style_context_add_provider(gtk_widget_get_style_context(w), GTK_STYLE_PROVIDER(checkColor),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
    gtk_header_bar_pack_end(GTK_HEADER_BAR(bar), check);

    more = iconButton("xopp-ellipsis", nullptr, _("Menu"));
    g_signal_connect_swapped(more, "clicked", G_CALLBACK(+[](TitleBar* self) { self->openMenu(); }), this);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(bar), more);

    onlyPage = iconButton("xopp-only-page", nullptr, _("Show only the page"));
    g_signal_connect_swapped(onlyPage, "clicked", G_CALLBACK(+[](TitleBar* self) {
                                 if (self->editor.onlyPage) {
                                     self->editor.onlyPage();
                                 }
                             }),
                             this);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(bar), onlyPage);

    search = iconButton("xopp-search", "win.command-palette", _("Search notebooks and commands"));
    gtk_header_bar_pack_end(GTK_HEADER_BAR(bar), search);

    pageButton = gtk_button_new();
    pageLabel = gtk_label_new("");
    gtk_container_add(GTK_CONTAINER(pageButton), pageLabel);
    gtk_widget_set_valign(pageButton, GTK_ALIGN_CENTER);
    gtk_widget_set_focus_on_click(pageButton, false);
    addClass(pageButton, "amb-tb-page");
    setPagesShown(false);
    g_signal_connect_swapped(pageButton, "clicked", G_CALLBACK(+[](TitleBar* self) {
                                 if (self->editor.togglePages) {
                                     self->editor.togglePages();
                                 }
                             }),
                             this);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(bar), pageButton);
    setPage(0, 1);

#ifdef __APPLE__
    holder = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(holder), bar, true, true, 0);
#else
    holder = bar;
#endif
    gtk_widget_show_all(holder);
    rebuildTabs();
}

namespace {
/// Whether the point (x, y) of `from` falls on `target`, a widget inside it
bool overWidget(GtkWidget* from, GtkWidget* target, double x, double y) {
    int tx = 0, ty = 0;
    if (!gtk_widget_translate_coordinates(from, target, static_cast<int>(x), static_cast<int>(y), &tx, &ty)) {
        return false;
    }
    GtkAllocation a;
    gtk_widget_get_allocation(target, &a);
    return tx >= 0 && ty >= 0 && tx < a.width && ty < a.height;
}
}  // namespace

void TitleBar::openTabMenu(GtkWidget* tab, size_t index) {
    GtkWidget* box = moreMenu.begin(tab, GTK_POS_BOTTOM, MENU_WIDTH);
    // the notebook in the window is not beside itself, and one beside is there already
    if (onBeside && index < items.size() && !items[index].active && !items[index].beside) {
        moreMenu.addCallItem(box, "xopp-columns-2", _("Open beside"), [this, index] { onBeside(index); });
    }
    moreMenu.addItem(box, "xopp-x", _("Close"), "close-tab", g_variant_new_uint64(index));
    moreMenu.popup();
}

void TitleBar::openMenu() {
    GtkWidget* box = moreMenu.begin(more, GTK_POS_BOTTOM, MENU_WIDTH);
    if (!editorShown) {
        moreMenu.addItem(box, "xopp-file-plus", C_("Title bar menu", "New notebook"), "new-file", nullptr);
        moreMenu.addItem(box, "xopp-folder", C_("Title bar menu", "Open…"), "open", nullptr);
        moreMenu.addItem(box, "xopp-file-down", C_("Title bar menu", "Annotate a PDF…"), "annotate-pdf", nullptr);
        moreMenu.addItem(box, "xopp-edit-undo", C_("Title bar menu", "Reopen closed tab"), "reopen-closed-tab",
                         nullptr);
        moreMenu.addSeparator(box);
        moreMenu.addItem(box, "xopp-search", C_("Title bar menu", "Every command"), "command-palette", nullptr);
        moreMenu.addItem(box, "xopp-settings", C_("Title bar menu", "Settings"), "app.preferences", nullptr);
        moreMenu.addItem(box, "xopp-book", C_("Title bar menu", "About Ambitus"), "app.about", nullptr);
        moreMenu.popup();
        return;
    }

    moreMenu.addItem(box, "xopp-columns-2", C_("Title bar menu", "Open beside…"), "open-beside", nullptr);
    if (!board) {
        if (editor.newPage) {
            moreMenu.addCallItem(box, "xopp-file-plus", C_("Title bar menu", "New page…"), [this] {
                // once this menu is gone: the other one hangs from the same button
                g_idle_add(
                        +[](gpointer d) -> gboolean {
                            auto* self = static_cast<TitleBar*>(d);
                            self->editor.newPage(self->more);
                            return G_SOURCE_REMOVE;
                        },
                        this);
            });
        }
        if (editor.fillPaper) {
            moreMenu.addSubmenuItem(box, "xopp-square", C_("Title bar menu", "Change the paper"),
                                    [this](GtkWidget* sub) { editor.fillPaper(moreMenu, sub); });
        }
    }
    if (editor.fillLayers) {
        moreMenu.addSubmenuItem(box, "xopp-layers", C_("Title bar menu", "Layers"),
                                [this](GtkWidget* sub) { editor.fillLayers(moreMenu, sub); });
    }
    if (editor.zoomPercent) {
        const std::string zoom = std::string(C_("Title bar menu", "Zoom")) + " · " +
                                 std::to_string(editor.zoomPercent()) + "%";
        moreMenu.addSubmenuItem(box, "xopp-zoom-in", zoom.c_str(), [this](GtkWidget* sub) {
            moreMenu.addItem(sub, "xopp-zoom-in", C_("Title bar menu", "Closer"), "zoom-in", nullptr);
            moreMenu.addItem(sub, "xopp-zoom-out", C_("Title bar menu", "Farther"), "zoom-out", nullptr);
            moreMenu.addItem(sub, "xopp-zoom-original", C_("Title bar menu", "Actual size"), "zoom-100", nullptr);
            moreMenu.addItem(sub, "xopp-zoom-fit-best", C_("Title bar menu", "The width of the window"), "zoom-fit",
                             g_variant_new_boolean(true));
        });
    }
    moreMenu.addSeparator(box);
    moreMenu.addItem(box, "xopp-convert-text", C_("Title bar menu", "Convert the selection to text"),
                     "convert-to-text", nullptr);
    moreMenu.addItem(box, "xopp-history", C_("Title bar menu", "Versions of this notebook"), "earlier-versions",
                     nullptr);
    moreMenu.addItem(box, "xopp-presentation", C_("Title bar menu", "Present"), "presentation-mode",
                     g_variant_new_boolean(true));
    moreMenu.addSeparator(box);
    moreMenu.addItem(box, "xopp-file-down", C_("Title bar menu", "Export as PDF…"), "export-as-pdf", nullptr);
    moreMenu.addItem(box, "xopp-edit-copy", C_("Title bar menu", "Save a copy as…"), "save-as", nullptr);
    for (size_t i = 0; i < items.size(); i++) {
        if (items[i].active && items[i].renamable && onRename) {
            moreMenu.addCallItem(box, "xopp-tool-pencil", C_("Title bar menu", "Rename…"), [this, i] { onRename(i); });
        }
    }
    moreMenu.addSeparator(box);
    moreMenu.addItem(box, "xopp-search", C_("Title bar menu", "Every command"), "command-palette", nullptr);
    moreMenu.addItem(box, "xopp-settings", C_("Title bar menu", "Settings"), "app.preferences", nullptr);
    moreMenu.popup();
}

void TitleBar::refreshEditorButtons() {
    gtk_widget_set_visible(pageButton, editorShown && !board);
    for (GtkWidget* w: {search, onlyPage}) {
        gtk_widget_set_visible(w, editorShown);
    }
    gtk_widget_set_visible(check, editorShown && checkShown);
}

void TitleBar::setEditorShown(bool editor) {
    const bool changed = editor != editorShown;
    editorShown = editor;
    refreshEditorButtons();
    // a click on the active tab comes here too: rebuilding then would take the tab away before its double click
    if (changed) {
        rebuildTabs();
    }
}

void TitleBar::setBoard(bool isBoard) {
    board = isBoard;
    refreshEditorButtons();
}

void TitleBar::setCheckShown(bool shown) {
    checkShown = shown;
    refreshEditorButtons();
}

void TitleBar::setHidden(bool hide) {
    hidden = hide;
    gtk_widget_set_visible(holder, !hidden);
#ifdef __APPLE__
    macwindow::setSystemButtonsHidden(window, hidden);
    if (contentTop && gtk_widget_get_parent(bar) == contentTop) {
        gtk_widget_set_visible(contentTop, !hidden);  // full screen: the bar is in the window
    }
#endif
}

void TitleBar::setPage(size_t page, size_t count) {
    gchar* text = g_strdup_printf(_("Page %d of %d"), static_cast<int>(page) + 1, static_cast<int>(count));
    gtk_label_set_text(GTK_LABEL(pageLabel), text);
    g_free(text);
}

void TitleBar::setPagesShown(bool shown) {
    gtk_widget_set_tooltip_text(pageButton, shown ? _("Hide the pages") : _("Show the pages"));
    auto* style = gtk_widget_get_style_context(pageButton);
    if (shown) {
        gtk_style_context_add_class(style, "on");
    } else {
        gtk_style_context_remove_class(style, "on");
    }
}

void TitleBar::colorCheck() {
    std::string css;
    GdkRGBA c;
    for (auto const& it: items) {
        if (it.active && !it.color.empty() && gdk_rgba_parse(&c, it.color.c_str())) {
            auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
            const double light = .2126 * linear(c.red) + .7152 * linear(c.green) + .0722 * linear(c.blue);
            // the text that reads better on it: the black of the Summa (light .008) or white
            const char* ink = (light + .05) / .058 > 1.05 / (light + .05) ? "#161616" : "#ffffff";
            css = "* { color: " + std::string(ink) + "; } button { background: " + it.color +
                  "; } button:hover { background: shade(" + it.color + ", 1.06); } button:active { background: shade(" +
                  it.color + ", .94); }";
        }
    }
    gtk_css_provider_load_from_data(checkColor, css.c_str(), -1, nullptr);
}

void TitleBar::setTabCallbacks(std::function<void(size_t)> activate, std::function<void(size_t)> close) {
    onActivate = std::move(activate);
    onClose = std::move(close);
}

void TitleBar::setRenameCallback(std::function<void(size_t)> rename) { onRename = std::move(rename); }

void TitleBar::setBesideCallback(std::function<void(size_t)> beside) { onBeside = std::move(beside); }

void TitleBar::closeLater(size_t index) {
    if (!onClose) {
        return;
    }
    // after the click is done with the button: closing rebuilds the strip
    using Call = std::pair<std::function<void(size_t)>, size_t>;
    g_idle_add_full(
            G_PRIORITY_DEFAULT_IDLE,
            +[](gpointer d) -> gboolean {
                auto* c = static_cast<Call*>(d);
                c->first(c->second);
                return G_SOURCE_REMOVE;
            },
            new Call(onClose, index), [](gpointer d) { delete static_cast<Call*>(d); });
}

void TitleBar::setTabs(std::vector<TabItem> newItems) {
    if (newItems == items) {
        return;  // called after every stroke (with the window title)
    }
    items = std::move(newItems);
    rebuildTabs();
    colorCheck();
}

/// The active tab is in bold: the others keep the room of the bold name, or they would move at every click
static void keepRoomForBold(GtkWidget* label) {
    int width[2] = {0, 0};
    const PangoWeight weights[2] = {PANGO_WEIGHT_NORMAL, PANGO_WEIGHT_SEMIBOLD};
    for (int i = 0; i < 2; i++) {
        PangoLayout* layout = gtk_widget_create_pango_layout(label, gtk_label_get_text(GTK_LABEL(label)));
        PangoAttrList* attrs = pango_attr_list_new();
        pango_attr_list_insert(attrs, pango_attr_weight_new(weights[i]));
        pango_layout_set_attributes(layout, attrs);
        pango_layout_get_pixel_size(layout, &width[i], nullptr);
        pango_attr_list_unref(attrs);
        g_object_unref(layout);
    }
    gtk_widget_set_margin_end(label, std::max(0, width[1] - width[0]));
}

void TitleBar::rebuildTabs() {
    for (GtkWidget* box: {home, strip}) {
        gtk_container_foreach(GTK_CONTAINER(box), [](GtkWidget* w, gpointer) { gtk_widget_destroy(w); }, nullptr);
    }
    std::vector<GtkWidget*> plainNames;

    activeTab = nullptr;
    libraryTab = gtk_button_new();
    GtkWidget* lbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_container_add(GTK_CONTAINER(lbox), gtk_image_new_from_icon_name("xopp-book", GTK_ICON_SIZE_MENU));
    GtkWidget* libraryName = gtk_label_new(_("Library"));
    gtk_container_add(GTK_CONTAINER(lbox), libraryName);
    gtk_container_add(GTK_CONTAINER(libraryTab), lbox);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(libraryTab), "win.library");
    addClass(libraryTab, "amb-tab");
    // the right button of the header bar opens the window menu, whose "Close" closes the whole window
    g_signal_connect(libraryTab, "button-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton* e, gpointer) -> gboolean {
                         return e->button == GDK_BUTTON_SECONDARY;
                     }),
                     nullptr);
    if (!editorShown) {
        addClass(libraryTab, "active");
    } else {
        plainNames.push_back(libraryName);
    }
    gtk_box_pack_start(GTK_BOX(home), libraryTab, false, false, 0);

    for (size_t i = 0; i < items.size(); i++) {
        const auto& it = items[i];
        GtkWidget* tab = gtk_button_new();
        addClass(tab, "amb-tab");
        if (it.active && editorShown) {
            addClass(tab, "active");
            activeTab = tab;
        }
        gtk_widget_set_tooltip_text(tab, it.title.c_str());
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 7);

        GtkWidget* dot = gtk_drawing_area_new();
        gtk_widget_set_size_request(dot, 7, 7);
        gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
        g_object_set_data_full(G_OBJECT(dot), "amb-color", g_strdup(it.color.c_str()), g_free);
        g_signal_connect(dot, "draw", G_CALLBACK(+[](GtkWidget* w, cairo_t* cr, gpointer) -> gboolean {
                             const char* c = static_cast<const char*>(g_object_get_data(G_OBJECT(w), "amb-color"));
                             GdkRGBA rgba;
                             if (!c || !*c || !gdk_rgba_parse(&rgba, c)) {
                                 // no course: the colour of the text, faint
                                 gtk_style_context_get_color(gtk_widget_get_style_context(w),
                                                             gtk_widget_get_state_flags(w), &rgba);
                                 rgba.alpha *= .35;
                             }
                             gdk_cairo_set_source_rgba(cr, &rgba);
                             cairo_arc(cr, 3.5, 3.5, 3.5, 0, 2 * G_PI);
                             cairo_fill(cr);
                             return false;
                         }),
                         nullptr);
        gtk_container_add(GTK_CONTAINER(box), dot);
        if (it.beside) {
            // the notebook beside the one in the window: the same mark as on its pane
            gtk_container_add(GTK_CONTAINER(box), gtk_image_new_from_icon_name("xopp-columns-2", GTK_ICON_SIZE_MENU));
        }

        GtkWidget* label = gtk_label_new((it.modified ? it.title + " •" : it.title).c_str());
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(label), 24);
        // how narrow the tab may get; a short name takes only its own room
        gtk_label_set_width_chars(GTK_LABEL(label), static_cast<int>(std::min<glong>(
                                                            8, g_utf8_strlen(gtk_label_get_text(GTK_LABEL(label)), -1))));
        gtk_container_add(GTK_CONTAINER(box), label);
        g_object_set_data(G_OBJECT(tab), "amb-name", label);
        if (activeTab != tab) {
            plainNames.push_back(label);
        }

        if (it.closable) {
            GtkWidget* x = gtk_button_new_from_icon_name("xopp-x", GTK_ICON_SIZE_MENU);
            addClass(x, "amb-tab-close");
            gtk_widget_set_tooltip_text(x, _("Close"));
            gtk_widget_set_valign(x, GTK_ALIGN_CENTER);
            gtk_container_add(GTK_CONTAINER(box), x);
            // GtkButton puts its input window over its children: the x never gets the click, the tab does
            g_object_set_data(G_OBJECT(tab), "amb-close", x);
        }
        gtk_container_add(GTK_CONTAINER(tab), box);

        g_object_set_data(G_OBJECT(tab), "amb-index", GSIZE_TO_POINTER(i));
        g_signal_connect(tab, "clicked", G_CALLBACK(+[](GtkWidget* w, TitleBar* self) {
                             size_t i = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(w), "amb-index"));
                             if (self->onActivate) {
                                 self->onActivate(i);
                             }
                         }),
                         this);
        // the middle button closes, as in a browser, and so does the left one on the x
        g_signal_connect(tab, "button-release-event",
                         G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, TitleBar* self) -> gboolean {
                             size_t i = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(w), "amb-index"));
                             if (!self->onClose || i >= self->items.size() || !self->items[i].closable) {
                                 return false;
                             }
                             if (e->button == GDK_BUTTON_MIDDLE) {
                                 self->closeLater(i);
                                 return true;
                             }
                             auto* x = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(w), "amb-close"));
                             if (e->button == GDK_BUTTON_PRIMARY && x && overWidget(w, x, e->x, e->y)) {
                                 self->closeLater(i);  // the click still activates the tab, as closing does first
                             }
                             return false;
                         }),
                         this);
        // the right button: the menu of the tab, not the one of the window
        g_signal_connect(tab, "button-press-event",
                         G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, TitleBar* self) -> gboolean {
                             if (e->button != GDK_BUTTON_SECONDARY) {
                                 return false;
                             }
                             size_t i = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(w), "amb-index"));
                             if (i < self->items.size() && self->items[i].closable) {
                                 self->openTabMenu(w, i);
                             }
                             return true;
                         }),
                         this);
        // a double click on the name of a notebook's tab renames it (the first click has made the tab the active one)
        g_signal_connect(tab, "button-press-event",
                         G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, TitleBar* self) -> gboolean {
                             if (e->type != GDK_2BUTTON_PRESS || e->button != GDK_BUTTON_PRIMARY) {
                                 return false;
                             }
                             size_t i = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(w), "amb-index"));
                             auto* name = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(w), "amb-name"));
                             if (!self->onRename || i >= self->items.size() || !self->items[i].renamable || !name ||
                                 !overWidget(w, name, e->x, e->y)) {
                                 return false;
                             }
                             self->onRename(i);
                             return true;
                         }),
                         this);
        gtk_box_pack_start(GTK_BOX(strip), tab, false, false, 0);
    }

    gtk_widget_show_all(home);
    gtk_widget_show_all(strip);
    for (GtkWidget* label: plainNames) {
        keepRoomForBold(label);
    }
    revealActiveTab();
}

void TitleBar::revealActiveTab() {
    if (revealId) {
        return;
    }
    // once the new tabs have their places
    revealId = g_idle_add_full(
            GTK_PRIORITY_RESIZE + 5,
            +[](gpointer d) -> gboolean {
                auto* self = static_cast<TitleBar*>(d);
                self->revealId = 0;
                GtkAdjustment* scroll = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(self->scroller));
                // a tab just made has no place yet: moving the strip now would lose where it was
                if (!self->activeTab || gtk_widget_get_allocated_width(self->activeTab) <= 1) {
                    return G_SOURCE_REMOVE;
                }
                int x = 0;
                if (gtk_widget_translate_coordinates(self->activeTab, self->strip, 0, 0, &x, nullptr)) {
                    gtk_adjustment_clamp_page(scroll, x, x + gtk_widget_get_allocated_width(self->activeTab));
                }
                return G_SOURCE_REMOVE;
            },
            this, nullptr);
}

TitleBar::~TitleBar() {
    if (revealId) {
        g_source_remove(revealId);
    }
    g_object_unref(checkColor);
}

#ifdef __APPLE__
void TitleBar::setSystemFullscreen(bool on) {
    // GTK hides the title bar of a full screen window, and the tabs are in it: they go into the window meanwhile
    GtkWidget* from = on ? holder : contentTop;
    GtkWidget* to = on ? contentTop : holder;
    if (!contentTop || gtk_widget_get_parent(bar) != from) {
        return;
    }
    g_object_ref(bar);
    gtk_container_remove(GTK_CONTAINER(from), bar);
    gtk_box_pack_start(GTK_BOX(to), bar, true, true, 0);
    g_object_unref(bar);
    auto* style = gtk_widget_get_style_context(bar);
    if (on) {
        gtk_style_context_add_class(style, "amb-fullscreen");
        // F11 leaves only the page on screen, and tells it before the system starts to go full screen
        gtk_widget_set_visible(contentTop, !hidden);
    } else {
        gtk_style_context_remove_class(style, "amb-fullscreen");
        gtk_widget_hide(contentTop);
    }
}
#endif

}  // namespace ambitus

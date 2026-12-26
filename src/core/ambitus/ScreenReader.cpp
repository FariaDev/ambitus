#include "ScreenReader.h"

#include "gui/AmbitusTip.h"  // for overlayTipName

namespace ambitus::screenreader {

namespace {
constexpr auto NAMED = "amb-screen-reader-name";

/// Whether there is a text in it to read (an icon is not one, though GTK gives its file name)
auto hasText(GtkWidget* w) -> bool {
    if (GTK_IS_LABEL(w)) {
        return *gtk_label_get_text(GTK_LABEL(w)) != '\0';
    }
    bool found = false;
    if (GTK_IS_CONTAINER(w)) {
        gtk_container_foreach(
                GTK_CONTAINER(w),
                +[](GtkWidget* child, gpointer d) {
                    auto* f = static_cast<bool*>(d);
                    *f = *f || hasText(child);
                },
                &found);
    }
    return found;
}

/// What the tips say: the ones of Ambitus over the page, the tooltip of the control, or the one of the tool item
/// around it (the toolbars put it there). An entry says it in its placeholder.
auto tipOf(GtkWidget* w) -> std::string {
    if (std::string name = overlayTipName(w); !name.empty()) {
        return name;
    }
    for (GtkWidget* at: {w, gtk_widget_get_ancestor(w, GTK_TYPE_TOOL_ITEM)}) {
        if (at) {
            char* text = gtk_widget_get_tooltip_text(at);
            std::string tooltip = text ? text : "";
            g_free(text);
            if (!tooltip.empty()) {
                return tooltip;
            }
        }
    }
    const char* hint = GTK_IS_ENTRY(w) ? gtk_entry_get_placeholder_text(GTK_ENTRY(w)) : nullptr;
    return hint ? hint : "";
}

void nameControl(GtkWidget* w) {
    if (g_object_get_data(G_OBJECT(w), NAMED) || (GTK_IS_BUTTON(w) && hasText(w))) {
        return;
    }
    const std::string tip = tipOf(w);
    AtkObject* a = tip.empty() ? nullptr : gtk_widget_get_accessible(w);
    if (a) {
        atk_object_set_name(a, tip.c_str());
    }
}
}  // namespace

void nameControls() {
    // the class must exist for its signals to
    g_type_class_unref(g_type_class_ref(GTK_TYPE_WIDGET));
    g_signal_add_emission_hook(
            g_signal_lookup("map", GTK_TYPE_WIDGET), 0,
            +[](GSignalInvocationHint*, guint, const GValue* params, gpointer) -> gboolean {
                auto* w = GTK_WIDGET(g_value_get_object(params));
                if (GTK_IS_BUTTON(w) || GTK_IS_RANGE(w) || GTK_IS_ENTRY(w) || GTK_IS_SWITCH(w) ||
                    GTK_IS_COMBO_BOX(w)) {
                    nameControl(w);
                }
                return true;  // keep the hook
            },
            nullptr, nullptr);
}

void name(GtkWidget* w, const std::string& text) {
    g_object_set_data(G_OBJECT(w), NAMED, GINT_TO_POINTER(1));
    if (AtkObject* a = gtk_widget_get_accessible(w)) {
        atk_object_set_name(a, text.c_str());
    }
}

}  // namespace ambitus::screenreader

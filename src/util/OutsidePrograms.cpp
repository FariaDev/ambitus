#include "util/OutsidePrograms.h"

#include <string_view>

namespace xoj::outside {

auto changes(const std::map<std::string, std::string>& env) -> std::map<std::string, std::optional<std::string>> {
    std::map<std::string, std::optional<std::string>> out;
    const auto it = env.find("APPDIR");
    if (it == env.end() || it->second.empty()) {
        return out;
    }
    const std::string& appDir = it->second;
    auto inside = [&appDir](std::string_view p) {
        return p.substr(0, appDir.size()) == appDir && (p.size() == appDir.size() || p[appDir.size()] == '/');
    };
    for (const auto& [name, value]: env) {
        if (value.find(appDir) == std::string::npos) {
            continue;
        }
        // a list of folders keeps those of the system
        std::string kept;
        bool found = false;
        std::string_view rest = value;
        while (true) {
            const size_t colon = rest.find(':');
            const std::string_view part = rest.substr(0, colon);
            if (inside(part)) {
                found = true;
            } else if (!part.empty()) {
                kept += (kept.empty() ? "" : ":") + std::string(part);
            }
            if (colon == std::string_view::npos) {
                break;
            }
            rest.remove_prefix(colon + 1);
        }
        if (found) {
            out[name] = kept.empty() ? std::nullopt : std::optional<std::string>(kept);
        }
    }
    // set by the start script of the AppImage for the app alone, with no folder in them
    for (const char* name: {"GTK_THEME", "GDK_BACKEND"}) {
        if (env.count(name)) {
            out[name] = std::nullopt;
        }
    }
    return out;
}

static auto changesNow() -> std::map<std::string, std::optional<std::string>> {
    std::map<std::string, std::string> env;
    gchar** names = g_listenv();
    for (gchar** n = names; *n; n++) {
        if (const gchar* v = g_getenv(*n)) {
            env[*n] = v;
        }
    }
    g_strfreev(names);
    return changes(env);
}

void clean(GSubprocessLauncher* launcher) {
    for (const auto& [name, value]: changesNow()) {
        if (value) {
            g_subprocess_launcher_setenv(launcher, name.c_str(), value->c_str(), true);
        } else {
            g_subprocess_launcher_unsetenv(launcher, name.c_str());
        }
    }
}

auto showUri(GtkWindow* window, const char* uri, GError** error) -> bool {
    const auto list = changesNow();
    if (list.empty()) {
        return gtk_show_uri_on_window(window, uri, gtk_get_current_event_time(), error);
    }
    GdkDisplay* display = window ? gtk_widget_get_display(GTK_WIDGET(window)) : gdk_display_get_default();
    GdkAppLaunchContext* context = gdk_display_get_app_launch_context(display);
    gdk_app_launch_context_set_timestamp(context, gtk_get_current_event_time());
    for (const auto& [name, value]: list) {
        if (value) {
            g_app_launch_context_setenv(G_APP_LAUNCH_CONTEXT(context), name.c_str(), value->c_str());
        } else {
            g_app_launch_context_unsetenv(G_APP_LAUNCH_CONTEXT(context), name.c_str());
        }
    }
    const bool ok = g_app_info_launch_default_for_uri(uri, G_APP_LAUNCH_CONTEXT(context), error);
    g_object_unref(context);
    return ok;
}

}  // namespace xoj::outside

#include "AppMenu.h"

#include <fstream>
#include <iterator>
#include <system_error>

#include <glib.h>

#include "control/Control.h"
#include "control/settings/Settings.h"
#include "gui/MainWindow.h"
#include "util/PathUtil.h"     // for fromGFilename
#include "util/StringUtils.h"  // for char_cast
#include "util/i18n.h"

namespace ambitus::appmenu {
namespace {
/// The name that Summa opens it by, the same of the packages
constexpr auto ID = "io.github.fariadev.Ambitus";
/// Tells the entry written here from the one of a package or of a program that keeps AppImages
constexpr auto MARK = "X-Ambitus-AppImage=true";

fs::path entryPath(const Places& p) { return p.data / "applications" / (std::string(ID) + ".desktop"); }
fs::path iconPath(const Places& p) {
    return p.data / "icons" / "hicolor" / "scalable" / "apps" / (std::string(ID) + ".svg");
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

/// The values of the entry are strings, where the backslash is an escape too
std::string escaped(const std::string& value) {
    std::string out;
    for (char c: value) {
        out += c == '\\' ? "\\\\" : c == '\n' ? "\\n" : std::string(1, c);
    }
    return out;
}

std::string entryText(const Places& p) {
    const std::string file(char_cast(p.appImage.u8string()));
    return std::string("[Desktop Entry]\nType=Application\nName=Ambitus\n") +
           "Comment=" + escaped(_("Handwritten notebooks")) + "\n" +  //
           "Exec=" + escaped(execPath(file)) + " %f\n" +              //
           "TryExec=" + escaped(file) + "\n" +                        //
           "Icon=" + ID + "\n" +                                      //
           "StartupWMClass=" + ID + "\n" +                            //
           "Terminal=false\nStartupNotify=true\nCategories=Office;GNOME;GTK;\n" + MARK + "\n";
}
}  // namespace

Places places() {
    Places p;
#ifdef __linux__
    const char* file = g_getenv("APPIMAGE");
    const char* dir = g_getenv("APPDIR");
    std::error_code ec;
    // another AppImage may have started Ambitus and left its variables: the program has to be inside of the folder
    if (!file || !dir || !fs::is_regular_file(file, ec)) {
        return p;
    }
    const fs::path folder = fs::canonical(dir, ec);
    const fs::path self = ec ? fs::path() : fs::read_symlink("/proc/self/exe", ec);
    const std::string inside = folder.string() + "/";
    if (ec || self.string().compare(0, inside.size(), inside) != 0) {
        return p;
    }
    p.appImage = fs::absolute(file, ec);
    p.icon = folder / "usr" / "share" / "icons" / "hicolor" / "scalable" / "apps" / (std::string(ID) + ".svg");
    p.data = Util::fromGFilename(g_get_user_data_dir());
#endif
    return p;
}

std::string execPath(const std::string& path) {
    // GLib looks for the program under the name as written, "%%" and all: with a "%" the path goes as an argument
    std::string out = path.find('%') != std::string::npos ? "env \"" : "\"";
    for (char c: path) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') {
            out += '\\';
        } else if (c == '%') {
            out += '%';
        }
        out += c;
    }
    return out + "\"";
}

bool added(const Places& p) { return read(entryPath(p)).find(MARK) != std::string::npos; }

std::string add(const Places& p) {
    const fs::path entry = entryPath(p);
    std::error_code ec;
    if (fs::exists(entry, ec) && !added(p)) {
        return {};  // the menu has Ambitus already, put there by another program
    }
    fs::create_directories(entry.parent_path(), ec);
    if (!ec) {
        fs::create_directories(iconPath(p).parent_path(), ec);
    }
    if (ec) {
        return ec.message();
    }
    fs::copy_file(p.icon, iconPath(p), fs::copy_options::overwrite_existing, ec);  // without it there is a plain icon
    const std::string text = entryText(p);
    GError* error = nullptr;
    if (!g_file_set_contents(char_cast(entry.u8string().c_str()), text.c_str(), static_cast<gssize>(text.size()),
                             &error)) {
        std::string why = error->message;
        g_error_free(error);
        return why;
    }
    return {};
}

std::string remove(const Places& p) {
    if (!added(p)) {
        return {};
    }
    std::error_code ec;
    fs::remove(entryPath(p), ec);
    if (ec) {
        return ec.message();
    }
    fs::remove(iconPath(p), ec);
    return {};
}

void follow(const Places& p) {
    if (!p.appImage.empty() && added(p) && read(entryPath(p)) != entryText(p)) {
        add(p);
    }
}

void offer(Control* control) {
    Settings* settings = control->getSettings();
    if (settings->getAmbitusMenuOffered()) {
        return;
    }
    const Places p = places();
    std::error_code ec;
    if (p.appImage.empty() || fs::exists(entryPath(p), ec)) {
        return;
    }
    settings->setAmbitusMenuOffered(true);
    control->getWindow()->showToastAction(
            _("Put Ambitus in the applications menu, so that Summa opens it by itself?"), _("Put"),
            [control, p] {
                const std::string error = add(p);
                if (error.empty()) {
                    control->getWindow()->showToast(_("Ambitus is in the applications menu."));
                } else {
                    control->getWindow()->showToastError(_("Could not put Ambitus in the applications menu."), error);
                }
            },
            false);
}

}  // namespace ambitus::appmenu

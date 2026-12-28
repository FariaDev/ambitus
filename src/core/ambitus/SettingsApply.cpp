/*
 * Ambitus
 *
 * @license GNU GPLv2 or later
 */

#include "SettingsApply.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

#include <glib.h>
#include <gtk/gtk.h>

#include "ambitus/Backup.h"
#include "ambitus/SettingsRows.h"
#include "control/Control.h"
#include "control/actions/ActionDatabase.h"
#include "control/settings/Settings.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "library/SummaCourses.h"
#include "util/StringUtils.h"

namespace ambitus::settingsapply {

int languageIndex(const std::string& preferred) {
    std::string lang = preferred;
    if (lang.empty()) {
        const char* const* names = g_get_language_names();
        lang = names && names[0] ? names[0] : "";
    }
    if (lang.rfind("pt", 0) == 0) {
        return 0;
    }
    if (lang.rfind("en", 0) == 0) {
        return 1;
    }
    return -1;
}

int themeIndex(Control* ctrl) {
    switch (ctrl->getSettings()->getThemeVariant()) {
        case THEME_VARIANT_FORCE_LIGHT:
            return 1;
        case THEME_VARIANT_FORCE_DARK:
            return 2;
        default:
            return 0;
    }
}

std::string summaVault() {
    std::error_code ec;
    const fs::path config = library::summaConfigPath();
    if (!fs::exists(config, ec)) {
        return {};
    }
    std::ifstream in(config, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return settingsrows::vaultPathOf(out.str());
}

bool summaInstalled() {
    std::error_code ec;
    return fs::exists(library::summaConfigPath(), ec);
}

void applyTheme(Control* ctrl, int index) {
    ctrl->getSettings()->setThemeVariant(index == 1 ? THEME_VARIANT_FORCE_LIGHT :
                                         index == 2 ? THEME_VARIANT_FORCE_DARK :
                                                      THEME_VARIANT_USE_SYSTEM);
    if (auto* win = ctrl->getWindow()) {
        win->updateColorscheme();
    }
}

void applyLanguage(Control* ctrl, int index) {
    Settings* s = ctrl->getSettings();
    s->setPreferredLocale(index == 0 ? "pt_BR" : "en");
    s->customSettingsChanged();
    setenv("LANGUAGE", s->getPreferredLocale().c_str(), 1);
}

void inputChanged(Control* ctrl) {
    if (auto* win = ctrl->getWindow()) {
        win->setGtkTouchscreenScrollingForDeviceMapping();
        win->getXournal()->onSettingsChanged();
    }
    ctrl->initButtonTool();
}

void applyFingerMovesPage(Control* ctrl, bool moves) {
    ctrl->getSettings()->setTouchDrawingEnabled(!moves);
    ctrl->getActionDatabase()->setActionState(Action::TOGGLE_TOUCH_DRAWING, !moves);
    inputChanged(ctrl);
}

void applyPenRadial(Control* ctrl, bool radial) {
    ctrl->getSettings()->setAmbitusStylusRadial(radial);
    inputChanged(ctrl);
}

void applyNotebooksFolder(Control* ctrl, const fs::path& chosen) {
    Settings* s = ctrl->getSettings();
    const std::string before = s->getAmbitusNotebooksFolder();
    s->setAmbitusNotebooksFolder(std::string(char_cast(chosen.u8string())));
    ctrl->getBackup().folderChanged();
    if (auto* win = ctrl->getWindow()) {
        win->setLibraryFolder(chosen, fs::path(std::u8string(before.begin(), before.end())));
    }
}

}  // namespace ambitus::settingsapply

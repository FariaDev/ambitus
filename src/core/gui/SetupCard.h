/*
 * Ambitus
 *
 * The setup of the first time: one screen. At the left the ∂ of Summa, at the right where the notebooks live, the
 * language and the theme. Everything comes chosen, so "Open the library" is enough; the rest is in the Settings.
 *
 * It shows once: when the settings file did not exist before this opening (Settings::getAmbitusSetupDone). The choices
 * are written when it closes with the button (Esc keeps the defaults), the same settings the Settings screen writes
 * (ambitus/SettingsApply).
 *
 * The card owns itself: it goes away after it has faded out.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>

#include <gtk/gtk.h>

#include "filesystem.h"

class Control;

namespace ambitus {

class SetupCard {
public:
    /// Shows the card over the window once the main loop runs, when the setup was not done yet
    static void openIfFirstTime(Control* ctrl, GtkOverlay* overlay, GtkWindow* window);
    /// Opens the card now (nothing happens if it is open)
    static void open(Control* ctrl, GtkOverlay* overlay, GtkWindow* window);

    enum class Folder { SUMMA, OWN, PICKED };

private:
    SetupCard(Control* ctrl, GtkOverlay* overlay);
    ~SetupCard();

    void build(GtkOverlay* overlay);
    void show(GtkWindow* window);
    void buildBody();
    void buildFolders();
    void buildLook();         ///< the language and the theme
    void finish(bool apply);  ///< writes the choices (when `apply`), marks the setup as done and closes
    void chooseFolder();
    fs::path ownFolder() const;  ///< ~/Documents/Notebooks, the folder only of Ambitus
    void close();
    void scheduleDismantle();
    void dismantle();
    void onRevealerDestroyed();

    Control* ctrl;

    // the choices; they start from what is saved (and from the system)
    int language = -1;  ///< 0 Portuguese, 1 English, -1 another one that is left alone
    int initialLanguage = -1;
    int theme = 0;
    int initialTheme = 0;
    Folder folder = Folder::OWN;
    fs::path picked;
    std::string vault;  ///< the vault of Summa, empty when there is none

    GtkWidget* revealer = nullptr;
    GtkWidget* card = nullptr;
    GtkWidget* art = nullptr;
    GtkWidget* body = nullptr;
    GtkFileChooserNative* chooser = nullptr;
    GtkWidget* focusBack = nullptr;  ///< what had the focus before; weak
    guint dismantleSource = 0;
    guint artSource = 0;
    int wantedArt = 0;
    bool dismantling = false;
    bool closing = false;
};

}  // namespace ambitus

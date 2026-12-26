/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#include <fstream>

#include <gtest/gtest.h>

#include "control/settings/Settings.h"

TEST(SettingsTest, testLoadDoesNotThrowForNonExistingFilePath) {
    Settings settings{"non-existing-file-path"};
    EXPECT_NO_THROW(settings.load());
}

// Rudimentary test for Settings save/load - very crude
TEST(SettingsTest, testReadWrite) {
    auto saveReloadTest = [&](const fs::path& dir) {
        std::cout << "Test saving in " << dir << std::endl;
        const fs::path outPath = dir / "xournalpp-test-units_Settings_testReadWrite.xml";
        if (fs::exists(outPath)) {
            std::cout << "Removing file (already exist): " << dir << std::endl;
            fs::remove(outPath);
        };

        Settings settings(outPath);
        settings.transactionStart();
        settings.setAudioDisabled(true);               // bool
        settings.setDefaultSaveName(u8"foo/bar€_%H");  // u8string
        settings.setPreferredLocale("es");             // string
        PageTemplateSettings tp;
        tp.parse("xoj/"
                 "template\ncopyLastPageSettings=false\ncopyLastPageSize=true\nsize=5.123x8.764\nbackgroundType="
                 "cµßtom\nbackgroundTypeConfig=m1=3,®ændomString=↓↓↓\nbackgroundColor=#abcdef\n");
        settings.setPageTemplateSettings(tp);                          // string
        settings.setDisplayDpi(123);                                   // int
        settings.setStabilizerDrag(3.1415);                            // double
        settings.setBackgroundColor(Color(123, 45, 67));               // Color
        settings.setColorPaletteSetting("foo/bar€_palette");           // path
        settings.setEraserVisibility(ERASER_VISIBILITY_HOVER);         // enum
        settings.setFont(XojFont{"myfontname italic 34"});             // Font
        settings.latexSettings.editorFont = XojFont{"myfonttest 52"};  // Font
        settings.setPreloadPagesAfter(145);                            // unsigned int
        settings.transactionEnd();                                     // calls save()

        Settings loaded(outPath);
        loaded.load();

        // For each type, we test one that has been changed and one that should be default
        EXPECT_EQ(settings.isAudioDisabled(), loaded.isAudioDisabled());                                    // bool
        EXPECT_EQ(settings.isAutoloadPdfXoj(), loaded.isAutoloadPdfXoj());                                  // bool
        EXPECT_EQ(settings.getDefaultSaveName(), loaded.getDefaultSaveName());                              // u8string
        EXPECT_EQ(settings.getDefaultPdfExportName(), loaded.getDefaultPdfExportName());                    // u8string
        EXPECT_EQ(settings.getPreferredLocale(), loaded.getPreferredLocale());                              // string
        EXPECT_EQ(settings.getPageTemplateSettings(), loaded.getPageTemplateSettings());                    // string
        EXPECT_EQ(settings.getDisplayDpi(), loaded.getDisplayDpi());                                        // int
        EXPECT_EQ(settings.getAddHorizontalSpaceAmountLeft(), loaded.getAddHorizontalSpaceAmountLeft());    // int
        EXPECT_EQ(settings.getStabilizerDrag(), loaded.getStabilizerDrag());                                // double
        EXPECT_EQ(settings.getCursorHighlightBorderWidth(), loaded.getCursorHighlightBorderWidth());        // double
        EXPECT_EQ(settings.getBackgroundColor(), loaded.getBackgroundColor());                              // Color
        EXPECT_EQ(settings.getActiveSelectionColor(), loaded.getActiveSelectionColor());                    // Color
        EXPECT_EQ(settings.getColorPaletteSetting(), loaded.getColorPaletteSetting());                      // path
        EXPECT_EQ(settings.getLastOpenPath(), loaded.getLastOpenPath());                                    // path
        EXPECT_EQ(settings.getEraserVisibility(), loaded.getEraserVisibility());                            // enum
        EXPECT_EQ(settings.getActiveViewMode(), loaded.getActiveViewMode());                                // enum
        EXPECT_EQ(settings.getFont().getName(), loaded.getFont().getName());                                // Font
        EXPECT_EQ(settings.getFont().getSize(), loaded.getFont().getSize());                                // Font
        EXPECT_EQ(settings.latexSettings.editorFont.getName(), loaded.latexSettings.editorFont.getName());  // Font
        EXPECT_EQ(settings.latexSettings.editorFont.getSize(), loaded.latexSettings.editorFont.getSize());  // Font
        EXPECT_EQ(settings.getPreloadPagesAfter(), loaded.getPreloadPagesAfter());    // unsigned int
        EXPECT_EQ(settings.getPreloadPagesBefore(), loaded.getPreloadPagesBefore());  // unsigned int

        fs::remove(outPath);
    };
    saveReloadTest(fs::temp_directory_path());
}

// Ambitus: the bar of the tools starts at the bottom, simple, and remembers where it was put
TEST(SettingsTest, theBarOfTheToolsRemembersItsPlace) {
    const fs::path outPath = fs::temp_directory_path() / "xournalpp-test-units_Settings_bar.xml";
    fs::remove(outPath);
    Settings settings(outPath);
    EXPECT_TRUE(settings.getAmbitusBarSide().empty());  // the bottom, for the bar
    EXPECT_FALSE(settings.getAmbitusBarComplete());
    settings.setAmbitusBarSide("left");
    settings.setAmbitusBarComplete(true);
    settings.setAmbitusMarkerColors("fde047,86efac");
    Settings loaded(outPath);
    ASSERT_TRUE(loaded.load());
    EXPECT_EQ(loaded.getAmbitusBarSide(), "left");
    EXPECT_TRUE(loaded.getAmbitusBarComplete());
    EXPECT_EQ(loaded.getAmbitusMarkerColors(), "fde047,86efac");
    fs::remove(outPath);
}

// Ambitus: the column of the pages is closed by default and remembers that it was opened
TEST(SettingsTest, studioPagesColumnIsRememberedAndClosedByDefault) {
    const fs::path outPath = fs::temp_directory_path() / "xournalpp-test-units_Settings_studioPages.xml";
    if (fs::exists(outPath)) {
        fs::remove(outPath);
    }

    Settings settings(outPath);
    EXPECT_FALSE(settings.getAmbitusStudioPages());
    settings.setAmbitusStudioPages(true);  // calls save()

    Settings loaded(outPath);
    loaded.load();
    EXPECT_TRUE(loaded.getAmbitusStudioPages());

    fs::remove(outPath);
}

// Ambitus: what goes to Summa without a lasso selection is the part on screen by default, and the choice is remembered
TEST(SettingsTest, theSummaSendChoiceIsRememberedAndTheScreenByDefault) {
    const fs::path outPath = fs::temp_directory_path() / "xournalpp-test-units_Settings_summaSend.xml";
    if (fs::exists(outPath)) {
        fs::remove(outPath);
    }

    Settings settings(outPath);
    EXPECT_EQ(settings.getAmbitusSummaSend(), "screen");
    settings.setAmbitusSummaSend("page");  // calls save()

    Settings loaded(outPath);
    loaded.load();
    EXPECT_EQ(loaded.getAmbitusSummaSend(), "page");

    loaded.setAmbitusSummaSend("screen");
    Settings back(outPath);
    back.load();
    EXPECT_EQ(back.getAmbitusSummaSend(), "screen");

    fs::remove(outPath);
}

TEST(SettingsTest, theSettingsOfAmbitus1OpenWithoutTheClassicModeAndTheColouredIcons) {
    const fs::path outPath = fs::temp_directory_path() / "xournalpp-test-units_Settings_classic.xml";
    std::ofstream(outPath) << "<settings><property name=\"editorMode\" value=\"0\"/>"
                              "<property name=\"iconTheme\" value=\"iconsColor\"/>"
                              "<property name=\"ambitusNewPaper\" value=\"grid\"/></settings>";
    Settings settings(outPath);
    ASSERT_TRUE(settings.load());
    EXPECT_EQ(settings.getAmbitusNewPaper(), "grid");
    fs::remove(outPath);
}

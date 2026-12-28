/*
 * Ambitus: going back from Summa to the page that was sent (src/core/ambitus/ReturnToPage.h)
 *
 * @license GNU GPLv2 or later
 */

#include <fstream>
#include <string>

#include <glib.h>
#include <gtest/gtest.h>
#include <zlib.h>

#include "ambitus/ReturnToPage.h"
#include "gui/Flight.h"
#include "library/InkReader.h"
#include "model/XojPage.h"
#include "util/PathUtil.h"

#include "filesystem.h"

using namespace ambitus;
using namespace ambitus::library;

namespace {
constexpr auto ID = "0123456789abcdef";

struct TempFolder {
    TempFolder() {
        gchar* dir = g_dir_make_tmp("ambitus-return-XXXXXX", nullptr);
        path = fs::canonical(Util::fromGFilename(dir));
        g_free(dir);
    }
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    fs::path path;
};

void notebook(const fs::path& file, const std::string& id, size_t before = 0) {
    fs::create_directories(file.parent_path());
    const std::string xml = "<xournal>" + std::string(before, ' ') + "<page width=\"1\" ambitusPage=\"" + id + "\"/>";
    gzFile out = gzopen(file.string().c_str(), "w");
    gzwrite(out, xml.data(), static_cast<unsigned>(xml.size()));
    gzclose(out);
}
}  // namespace

TEST(ReturnToPage, aPageKeepsItsIdAndACopyIsAnotherPage) {
    XojPage page(100, 100);
    bool isNew = false;
    const std::string id = returnpage::ensureId(page, &isNew);
    EXPECT_TRUE(isNew);
    EXPECT_TRUE(returnpage::isId(id));
    EXPECT_EQ(returnpage::ensureId(page, &isNew), id);
    EXPECT_FALSE(isNew);
    EXPECT_TRUE(XojPage(page).getAmbitusId().empty());
}

TEST(ReturnToPage, onlyWhatLooksLikeAnIdIsOne) {
    EXPECT_TRUE(returnpage::isId(ID));
    EXPECT_FALSE(returnpage::isId(""));
    EXPECT_FALSE(returnpage::isId("0123456789abcde"));
    EXPECT_FALSE(returnpage::isId("0123456789abcde\""));
}

TEST(ReturnToPage, thePageIsFoundWhereverTheReadCutsTheFile) {
    TempFolder tmp;
    for (size_t before: {size_t{0}, size_t{65500}, size_t{65510}, size_t{65520}, size_t{200000}}) {
        notebook(tmp.path / "a.xopp", ID, before);
        EXPECT_TRUE(returnpage::hasPage(tmp.path / "a.xopp", ID)) << before;
    }
    EXPECT_FALSE(returnpage::hasPage(tmp.path / "a.xopp", "fedcba9876543210"));
    EXPECT_FALSE(returnpage::hasPage(tmp.path / "none.xopp", ID));
}

TEST(ReturnToPage, aNotebookThatWasMovedIsFoundByItsPage) {
    TempFolder tmp;
    const fs::path asked = tmp.path / "Calculo" / "Limites.xopp";
    const fs::path renamed = tmp.path / "Fisica" / "Outro.xopp";
    notebook(renamed, ID);
    notebook(tmp.path / "Fisica" / "Limites.xopp", "fedcba9876543210");  // the same name is not enough
    EXPECT_TRUE(returnpage::findNotebook(asked, ID, {tmp.path}) == renamed);
    EXPECT_TRUE(returnpage::findNotebook(asked, "", {tmp.path}).empty());

    // a copy with the same name comes before one with another name
    const fs::path moved = tmp.path / "Quimica" / "Limites.xopp";
    notebook(moved, ID);
    EXPECT_TRUE(returnpage::findNotebook(asked, ID, {tmp.path}) == moved);

    // the one asked is there: nothing is looked for
    notebook(asked, "fedcba9876543210");
    EXPECT_TRUE(returnpage::findNotebook(asked, ID, {tmp.path}) == asked);
}

#ifndef _WIN32
TEST(ReturnToPage, summaAsksToOpenAPage) {
    const auto reply = parsePollReply(
            200, R"({"pedido":"a1b2","abrir":{"caminho":"/c/Limites.xopp","pagina":3,"paginaId":"0123456789abcdef",)"
                 R"("recorte":{"x":0,"y":10.5,"largura":300,"altura":200}}})");
    ASSERT_EQ(reply.kind, PollKind::Open);
    EXPECT_EQ(reply.id, "a1b2");
    ASSERT_TRUE(reply.open);
    EXPECT_TRUE(reply.open->notebook == fs::path("/c/Limites.xopp"));
    EXPECT_EQ(reply.open->page, 2U);
    EXPECT_EQ(reply.open->pageId, ID);
    ASSERT_TRUE(reply.open->crop);
    EXPECT_EQ(reply.open->crop->y, 10.5);

    const auto whole = parsePollReply(200, R"({"pedido":"a1b2","abrir":{"caminho":"/c/L.xopp","pagina":1}})");
    ASSERT_TRUE(whole.open);
    EXPECT_FALSE(whole.open->crop);
}

TEST(ReturnToPage, aRequestThatMakesNoSenseIsAnsweredAsSuch) {
    for (const char* open:
         {R"({"caminho":"L.xopp","pagina":1})", R"({"caminho":"/c/L.pdf","pagina":1})", R"({"caminho":"/c/L.xopp"})",
          R"({"caminho":"/c/L.xopp","pagina":0})", R"({"caminho":"/c/L.xopp","pagina":1.5})", R"("texto")", "null"}) {
        const auto reply = parsePollReply(200, std::string(R"({"pedido":"a1b2","abrir":)") + open + "}");
        EXPECT_EQ(reply.kind, PollKind::Open) << open;  // never taken for a "Check", that would send the page
        EXPECT_FALSE(reply.open) << open;
    }
}

TEST(ReturnToPage, whatSummaIsTold) {
    EXPECT_EQ(openAnswerJson("a1b2", {OpenError::None, "/c/L.xopp", 2, false}),
              R"({"pedido":"a1b2","aberto":true,"caminho":"/c/L.xopp","pagina":3,"exata":false})");
    EXPECT_EQ(openAnswerJson("a1b2", {OpenError::NoNotebook, {}, 0, true}),
              R"({"pedido":"a1b2","erro":"caderno-nao-encontrado"})");
}
#endif

TEST(ReturnToPage, theIdGoesWithThePage) {
    EXPECT_EQ(pageSendJson("/c/L.xopp", 0, "L", "", std::nullopt, ID),
              R"({"caminho":"/c/L.xopp","pagina":1,"nome":"L","paginaId":"0123456789abcdef"})");
}

TEST(ReturnToPage, thePointingComesStaysAndGoes) {
    EXPECT_NEAR(pointingStrength(0), 0, 1e-6);
    EXPECT_NEAR(pointingStrength(.5), 1, 1e-6);
    EXPECT_NEAR(pointingStrength(1), 0, 1e-6);
}

#include "UndoAction.h"

#include <atomic>   // for atomic
#include <utility>  // for move

namespace {
std::atomic<std::uint64_t> nextId{1};
}

UndoAction::UndoAction(std::string className): className(std::move(className)), id(nextId++) {}

auto UndoAction::getPages() -> std::vector<PageRef> {
    std::vector<PageRef> pages;
    pages.push_back(this->page);
    return pages;
}

auto UndoAction::getClassName() const -> std::string const& { return this->className; }

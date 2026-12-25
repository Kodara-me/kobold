// SPDX-License-Identifier: MIT

#include "removalprompt.h"
#include "base/i18n.h"
#include "base/text.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "console.h"


namespace Kobold::Cli
{

std::map<std::string, bool> askRemovals(const std::vector<RemovalQuestion> &questions, const HiddenContent &hidden, bool *cancelled)
{
    *cancelled = false;
    // One letter per answer, translated with the prompt.
    const std::string removeKey = i18nc("@info answer letter for remove", "r");
    const std::string keepKey = i18nc("@info answer letter for keep", "k");
    const std::string removeAllKey = i18nc("@info answer letter for remove all", "a");
    const std::string keepAllKey = i18nc("@info answer letter for keep all", "l");
    const std::string cancelKey = i18nc("@info answer letter for cancel", "c");

    std::map<std::string, bool> answers;
    std::optional<RemovalQuestion::Case> currentCase;
    std::optional<bool> answerForAll;
    for (const RemovalQuestion &question : questions) {
        if (currentCase != question.kind) {
            currentCase = question.kind;
            answerForAll.reset();
            switch (question.kind) {
            case RemovalQuestion::Case::Deselected:
                printLine(i18n("These books left the selection; Komga still has them:"));
                break;
            case RemovalQuestion::Case::LocalDeselected:
                printLine(i18n("These local files left the selection; the computer still has them:"));
                break;
            case RemovalQuestion::Case::GoneFromKomga:
                printLine(i18n("Their library (Komga or a shelf) no longer has these books; the Kobo has the only copy:"));
                break;
            case RemovalQuestion::Case::LocalMissing:
                printLine(i18n("These local files are gone from the computer; the Kobo has the only copy:"));
                break;
            }
        }
        if (answerForAll) {
            answers.insert_or_assign(question.bookId, *answerForAll);
            continue;
        }
        const std::string name = hidden.book(question.bookId, question.seriesId, question.label);
        const std::string size = Text::dataSize(question.sizeBytes);
        const std::string prompt = question.removeByDefault()
            ? i18n("  %1 (%2) — [R]emove, [k]eep, remove [a]ll, keep a[l]l, [c]ancel? ", name, size)
            : i18n("  %1 (%2) — [r]emove, [K]eep, remove [a]ll, keep a[l]l, [c]ancel? ", name, size);
        for (;;) {
            const std::string answer = Text::toLower(readLine(prompt));
            if (answer.empty()) {
                answers.insert_or_assign(question.bookId, question.removeByDefault());
            } else if (answer.starts_with(removeKey)) {
                answers.insert_or_assign(question.bookId, true);
            } else if (answer.starts_with(keepKey)) {
                answers.insert_or_assign(question.bookId, false);
            } else if (answer.starts_with(removeAllKey)) {
                answerForAll = true;
                answers.insert_or_assign(question.bookId, true);
            } else if (answer.starts_with(keepAllKey)) {
                answerForAll = false;
                answers.insert_or_assign(question.bookId, false);
            } else if (answer.starts_with(cancelKey)) {
                *cancelled = true;
                return {};
            } else {
                continue;
            }
            break;
        }
    }
    return answers;
}

} // namespace Kobold::Cli

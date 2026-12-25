// SPDX-License-Identifier: MIT

#include "progressrunner.h"
#include "base/i18n.h"

#include <string>
#include <vector>

#include "exitcode.h"
#include "kobotarget.h"
#include "komgasession.h"
#include "parentalfilter.h"

#include "devicelocator.h"
#include "komgaclient.h"
#include "progresssync.h"


namespace Kobold
{

ProgressRunner::ProgressRunner(Settings *settings, ApiKeyStore *apiKeyStore, HttpClient *httpClient)
    : m_settings(settings)
    , m_apiKeyStore(apiKeyStore)
    , m_httpClient(httpClient)
{
}

ProgressRunner::~ProgressRunner() = default;

void ProgressRunner::run(const Options &options)
{
    m_options = options;


    const KoboTarget target = resolveConnectedTarget(m_settings, options.kobo, options.devicePath);
    if (!target.ok) {
        fail(target.exitCode, target.errorString);
        return;
    }
    const std::string deviceRoot = target.mountPoint;
    m_kobo = target.kobo.name;

    openKomgaSession(
        m_lifetime,
        m_settings,
        m_apiKeyStore,
        m_httpClient,
        [this, deviceRoot](const std::shared_ptr<KomgaClient> &client) {
            m_client = client;
            emitLine(i18n("Kobo: %1 at %2", m_kobo, deviceRoot));
            loadHiddenSeries(m_lifetime, m_settings, m_client.get(), !m_options.hideAdult, [this, deviceRoot](const std::vector<KomgaSeries> &adult) {
                m_options.hidden.seriesIds.merge(seriesIds(adult));
                m_sync = std::make_unique<ProgressSync>(m_client.get());
                m_sync->finished.connect([this](const ProgressReport &result) {
                    report(result);
                });
                m_sync->run(ProgressSync::Options{deviceRoot, m_options.dryRun, std::nullopt, m_options.hidden});
            });
        },
        [this](int exitCode, const std::string &message) {
            fail(exitCode, message);
        });
}

void ProgressRunner::report(const ProgressReport &report)
{
    if (report.outcome != ProgressReport::Outcome::Completed) {
        fail(UsageError, report.errorString);
        return;
    }

    for (const ProgressReport::Change &change : report.changes) {
        const std::string what = change.update.completed ? i18n("finished") : i18n("page %1", change.update.page.value_or(0));
        emitLine(formatted("  %1: %2", change.label, what));
    }
    for (const std::string &failure : report.failures) {
        emitError(failure);
    }

    if (m_options.dryRun) {
        emitLine(
            i18n("Dry run: %1 update(s) would be sent, %2 unchanged, %3 not placed by Kobold.", report.changes.size(), report.unchanged, report.unmatched));
    } else {
        emitLine(i18n("Updated %1, unchanged %2, unmatched %3, failed %4.", report.updated, report.unchanged, report.unmatched, report.failed));
    }
    if (report.withoutServer > 0) {
        emitLine(i18np("1 book from a shelf or the computer keeps its progress on the Kobo.",
                       "%1 books from shelves or the computer keep their progress on the Kobo.",
                       report.withoutServer));
    }
    finished(report.failed > 0 ? PartialFailure : Success);
}

void ProgressRunner::fail(int exitCode, const std::string &message)
{
    emitError(message);
    finished(exitCode);
}

} // namespace Kobold
